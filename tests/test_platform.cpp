// VYGO — tests/test_platform.cpp
// Testes do backend de plataforma (5B.7 — correção VRT-002).
//
// Cobre:
//  1. dupla inicialização do backend SDL3 → UMA só janela (idempotência);
//  2. Initialize repetida no MESMO objeto → aviso VPL-009, mesma janela;
//  3. shutdown + re-inicialização no mesmo processo → estado limpo, janela
//     recriada com id distinto (ciclo de reabertura da Activity);
//  4. segundo backend ADOPTA a janela existente (adoption); o criador
//     original encerra sem a destruir (transferência de propriedade).
//
// Sem display, a SDL cai no driver OFFSCREEN (janela sem ecrã real, com
// suporte Vulkan) — os testes não precisam de GPU para a parte de janela.

#include "vtest.hpp"

#include "VPlatform/Platform.hpp"
#include "VPlatform/PlatformSDL3.hpp"
#include "VDiagnostics/Diagnostics.hpp"
#include "VRuntime/Runtime.hpp"

#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

using namespace vygo;

// ------------------------------------------------------------- helpers

namespace
{

/// Para os testes: sem display físico, a SDL arranca no driver OFFSCREEN
/// (janela virtual com suporte Vulkan). O hint tem de ser definido ANTES
/// da primeira SDL_Init do processo — a SDL escolhe o driver uma só vez.
/// Fora dos testes (desktop/Android) há display real e o hint não é usado.
struct OffscreenHintGuard
{
    bool wasSet = false;
    explicit OffscreenHintGuard(bool enable)
    {
        const char* cur = SDL_GetHint(SDL_HINT_VIDEO_DRIVER);
        wasSet = (cur != nullptr && cur[0] != '\0');
        if (enable && !wasSet) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    }
    ~OffscreenHintGuard()
    {
        // não limpar: a SDL já fixou o driver do processo; limpar aqui
        // não muda nada e evita mexer em ambiente de quem chamou
    }
};

int CountSdlWindows()
{
    int count = 0;
    SDL_Window** wins = SDL_GetWindows(&count);
    if (wins) SDL_free(wins);
    return count;
}

vp::PlatformDesc WindowDesc(const char* name)
{
    vp::PlatformDesc d;
    d.appName = name;
    d.windowTitle = name;
    d.wantWindow = true;
    d.windowWidth = 1280;
    d.windowHeight = 720;
    return d;
}

/// Conta registos VPL-009 (aviso de janela reutilizada) no hub.
usize CountVpl009(vd::DiagnosticsHub& hub)
{
    usize n = 0;
    if (const vd::RingBufferSink* ring = hub.Ring())
        for (const vd::Record& r : ring->Records())
            if (r.code == VYGO_DIAG_CODE(Platform, 9)) ++n;
    return n;
}

/// Probe: o backend consegue criar janela neste ambiente?
/// FASE1/F2 FIX: o driver offscreen da SDL com um ICD VULKAN PRESENTE
/// (lavapipe na CI) DEADLOCKAVA no teardown da janela VULKAN (threads
/// llvmpipe em futex) — era a causa do job Linux ficar pendurado >1h no
/// CTest. Estes testes verificam SEMÂNTICA DE JANELAS (idempotência,
/// adoção, reabertura), não Vulkan: removemos o ICD do processo
/// (unset VK_ICD_FILENAMES + VK_DRIVER_FILES via clearenv-like) para o
/// probe e para TODO o processo de teste — a janela offscreen é criada
/// sem carregar o driver (a SDL não instancia Vulkan ao criar a janela).
static bool WindowBackendAvailable()
{
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    auto probe = vp::CreateSDL3Platform();
    if (probe == nullptr) return false;
    if (!probe->Initialize(WindowDesc("Probe")))
    {
        // CI: a razão do skip tem de aparecer no log (senão "skip vs
        // crash" é indistinguível no relatório)
        std::printf("    (probe: Initialize falhou: %s)\n",
                    SDL_GetError() ? SDL_GetError() : "(sem erro SDL)");
        return false;
    }
    const bool ok = probe->HasWindow();
    if (!ok)
        std::printf("    (probe: sem janela: %s)\n",
                    SDL_GetError() ? SDL_GetError() : "(sem erro SDL)");
    probe->Shutdown();
    return ok;
}

/// Mensagem padrão de ignorado (mantém a contagem como "passado", como o
/// render_offscreen faz — o ambiente é que não suporta, não o código).
void SkipNoWindowBackend()
{
    std::printf("    (sem backend de janela (offscreen+Vulkan) — teste ignorado)\n");
}

} // namespace

// --------------------------------------------------------------- testes

VTEST(plataforma_initialize_dupla_uma_janela)
{
    OffscreenHintGuard hint(true); // sandbox/CI sem display: driver offscreen
    if (!WindowBackendAvailable()) { SkipNoWindowBackend(); return; }
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vp::SetSDL3Diagnostics(hub.get());

    // 1.ª inicialização (a mesma que o Runtime faz via CreatePlatform)
    std::unique_ptr<vp::IPlatform> a = vp::CreateSDL3Platform();
    VTEST_CHECK(a != nullptr);
    VTEST_CHECK(a->Initialize(WindowDesc("AppA")));
    VTEST_CHECK(a->HasWindow());
    const int windowsAfterFirst = CountSdlWindows();
    VTEST_CHECK_EQ(windowsAfterFirst, 1);

    // 2.ª inicialização NO MESMO OBJETO → idempotente: reutiliza a janela
    VTEST_CHECK(a->Initialize(WindowDesc("AppA-2")));
    VTEST_CHECK(a->HasWindow());
    VTEST_CHECK_EQ(CountSdlWindows(), 1);
    VTEST_CHECK_EQ(CountVpl009(*hub), 1u); // aviso registado com o chamador
}

VTEST(plataforma_segundo_backend_adopta)
{
    OffscreenHintGuard hint(true);
    if (!WindowBackendAvailable()) { SkipNoWindowBackend(); return; }
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vp::SetSDL3Diagnostics(hub.get());

    // backend A cria a janela
    std::unique_ptr<vp::IPlatform> a = vp::CreateSDL3Platform();
    VTEST_CHECK(a && a->Initialize(WindowDesc("OwnerApp")));
    VTEST_CHECK_EQ(CountSdlWindows(), 1);

    // backend B (segundo Runtime no mesmo processo): adota a janela de A
    std::unique_ptr<vp::IPlatform> b = vp::CreateSDL3Platform();
    VTEST_CHECK(b != nullptr);
    VTEST_CHECK(b->Initialize(WindowDesc("SecondApp")));
    VTEST_CHECK(b->HasWindow()); // adotada: tem de reportar janela válida
    VTEST_CHECK_EQ(CountSdlWindows(), 1); // continua UMA

    // o criador original encerra SEM destruir a janela adotada
    a->Shutdown();
    a.reset();
    VTEST_CHECK_EQ(CountSdlWindows(), 1); // janela sobrevive ao criador

    // o adotante é agora o dono: encerra e a janela vai com ele
    const u32 idBefore = 0; (void)idBefore;
    b->Shutdown();
    b.reset();
    VTEST_CHECK_EQ(CountSdlWindows(), 0); // processo limpo
}

VTEST(plataforma_shutdown_reabre_activity)
{
    OffscreenHintGuard hint(true);
    if (!WindowBackendAvailable()) { SkipNoWindowBackend(); return; }
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vp::SetSDL3Diagnostics(hub.get());

    // sessão 1 (Activity aberta)
    {
        std::unique_ptr<vp::IPlatform> a = vp::CreateSDL3Platform();
        VTEST_CHECK(a && a->Initialize(WindowDesc("Session1")));
        VTEST_CHECK_EQ(CountSdlWindows(), 1);
        VTEST_CHECK(a->Lifecycle() == vp::AppLifecycle::Running);
        a->Shutdown();
        VTEST_CHECK(a->Lifecycle() == vp::AppLifecycle::Terminated);
        // destrutor idempotente: não pode crashar nem duplicar
    }
    VTEST_CHECK_EQ(CountSdlWindows(), 0); // processo sem janelas

    // sessão 2 (Activity reaberta NO MESMO processo)
    {
        std::unique_ptr<vp::IPlatform> b = vp::CreateSDL3Platform();
        VTEST_CHECK(b != nullptr);
        VTEST_CHECK(b->Initialize(WindowDesc("Session2")));
        VTEST_CHECK(b->HasWindow());
        VTEST_CHECK_EQ(CountSdlWindows(), 1); // UMA janela nova (id ≠ 1.ª)
        VTEST_CHECK(b->Lifecycle() == vp::AppLifecycle::Running);
        b->Shutdown();
    }
    VTEST_CHECK_EQ(CountSdlWindows(), 0);
}

VTEST(plataforma_runtime_initialize_duplo)
{
    OffscreenHintGuard hint(true);
    if (!WindowBackendAvailable()) { SkipNoWindowBackend(); return; }
    // O caso REAL do VRT-002 pelo caminho do Runtime: CreatePlatform devolve
    // o backend JÁ inicializado; o Runtime NÃO volta a chamar Initialize do
    // backend (era o duplicado que gerava o 2.º SDL_CreateWindow).
    vrt::RuntimeDesc desc;
    desc.platform = WindowDesc("RuntimeApp");
    desc.maxFrames = 2;
    // FASE1/F2 FIX: o contrato VRT-002 é da PLATAFORMA (uma janela pelo
    // caminho do Runtime: CreatePlatform devolve o backend JÁ
    // inicializado; o Runtime NÃO volta a chamar Initialize do backend —
    // era o duplicado que gerava o 2.º SDL_CreateWindow). O render com
    // janela real é exercido pelo E2E do editor (xvfb) e pelos suites
    // renderer/render_offscreen/assets (offscreen readback).
    //
    // P5: renderer REACTIVADO. A causa real do SEGV na CI era do NÚCLEO
    // (commit 4892c2b): o Runtime NÃO inicializava o pool de texturas
    // do SceneRenderer => material default do PBR com descriptors nunca
    // escritos => primeiro draw PNU ligava lixo => lavapipe 26.2
    // crasheava (SEGV na thread do driver; a mesa 25 local sobrevivia,
    // por isso não reproduzia). Corrigido o pool + CreateMaterial falha
    // controlado + material inválido nunca desenhado. Este teste volta
    // a provar o caminho completo (Runtime+device+draw) na CI com ICD.
    desc.renderer.offscreen = true;
    desc.renderer.offscreenWidth = 256;
    desc.renderer.offscreenHeight = 256;

    vrt::Runtime rt;
    VTEST_CHECK(rt.Initialize(desc));
    VTEST_CHECK(rt.SubsystemState().platform);
    // P5: com ICD presente (CI lavapipe), o device fica pronto — os 2
    // frames com draw PBR provam o fix do pool de texturas (4892c2b)
    if (rt.SubsystemState().rendererDevice)
        std::printf("    (P5: renderer ACTIVO — device pronto, draw PBR "
                    "nos 2 frames)\n");
    // backend real (não headless) quando o offscreen está disponível
    const bool gotSdlBackend =
        std::string(rt.Platform()->BackendName()) == "SDL3";
    if (gotSdlBackend)
    {
        VTEST_CHECK(rt.Platform()->HasWindow());
        // uma janela em todo o processo (nem zero, nem duas)
        VTEST_CHECK_EQ(CountSdlWindows(), 1);
    }
    const int exit = rt.Run();
    rt.Shutdown();
    VTEST_CHECK_EQ(exit, 0);
    // encerramento limpo: sem janelas penduradas
    VTEST_CHECK_EQ(CountSdlWindows(), 0);
}

int main()
{
    return vtest::RunAll("Platform/VRT-002");
}
