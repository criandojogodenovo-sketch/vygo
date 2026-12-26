// VYGO Engine — VPlatform/Platform.hpp
// Abstração de plataforma: inicialização, janela (quando aplicável),
// input e ciclo de vida. Marco 1: backend Headless nativo.
// Desktop com janela (SDL3) e Android (ANativeActivity) chegam no marco 2.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"

#include <memory>
#include <string>

namespace vygo::vp
{

// ------------------------------------------------------------------ lifecycle

/// Estados do ciclo de vida da aplicação (alinhados com Android).
enum class AppLifecycle : u8
{
    Uninitialized = 0,
    Running,       // visível e com input
    Paused,        // perdeu foco; parar simulação, manter estado
    Stopped,       // não visível; libertar recursos voláteis
    Terminated     // encerramento final
};

/// Configuração da plataforma no arranque.
struct PlatformDesc
{
    std::string appName    = "VYGO Application";
    std::string windowTitle = "VYGO";
    u32  windowWidth  = 1280;
    u32  windowHeight = 720;
    bool wantWindow   = false; // false => headless (CI, testes, servidor)
    bool vsync        = true;
};

/// Evento de input (estado instantâneo, sem dependências de SO).
enum class KeyAction : u8 { Down, Up };
enum class MouseButton : u8 { Left = 0, Right, Middle, Count };

struct KeyEvent
{
    u32        keyCode = 0; // código lógico VYGO (mapa próprio; ver Input.h)
    KeyAction  action  = KeyAction::Down;
};

struct MouseMoveEvent
{
    f32 x = 0.0f, y = 0.0f; // posição em pixels
    f32 dx = 0.0f, dy = 0.0f; // delta desde o último evento
};

struct MouseButtonEvent
{
    MouseButton button = MouseButton::Left;
    KeyAction   action = KeyAction::Down;
};

// -------------------------------------------------------------------- input

/// Estado agregado de input por frame (poll feito pela plataforma).
struct InputState
{
    bool  keyDown[256]      = {};
    bool  keyPressed[256]   = {}; // true apenas no frame em que ocorreu
    bool  mouseDown[static_cast<usize>(MouseButton::Count)]  = {};
    bool  mousePressed[static_cast<usize>(MouseButton::Count)] = {};
    f32   mouseX = 0.0f, mouseY = 0.0f;
    f32   mouseDX = 0.0f, mouseDY = 0.0f;
    f32   wheelDelta = 0.0f; // roda/pinch acumulada no frame (zoom)

    // ---- toque multi-dedo (Android/editor mobile; 5A.5/5B)
    // M9/A2: slots por dedo (0..7), atribuídos ao PRIMEIRO LIVRE no down
    // e mantidos até up — nunca indexados pelo fingerID do SO (Android:
    // ≥1, arbitrário). touchCount = nº REAL de dedos ATIVOS (buracos
    // possíveis no meio: slot 1 ativo com slot 0 livre conta 1). O
    // consumidor deve iterar touchDown[] — nunca assumir 0..count-1.
    static constexpr usize kMaxTouches = 8;
    u8    touchCount = 0; // dedos ativos (não limite de slots)
    f32   touchX[kMaxTouches] = {};
    f32   touchY[kMaxTouches] = {};
    bool  touchDown[kMaxTouches] = {};
    f32   touchDX[kMaxTouches] = {}; // M9/A2: delta desde o último evento
    f32   touchDY[kMaxTouches] = {};

    void EndFrame() // limpa transições "pressed" e deltas por dedo
    {
        for (auto& p : keyPressed) p = false;
        for (auto& p : mousePressed) p = false;
        mouseDX = mouseDY = 0.0f;
        wheelDelta = 0.0f;
        for (auto& d : touchDX) d = 0.0f;
        for (auto& d : touchDY) d = 0.0f;
    }

    /// Registra/atualiza um dedo no seu slot [0..kMaxTouches). Down conta
    /// (+1 se novo); up desconta (-1). touchCount = dedos ATIVOS.
    usize SetTouch(usize slot, f32 x, f32 y, bool down)
    {
        if (slot >= kMaxTouches) return kMaxTouches;
        if (down)
        {
            if (!touchDown[slot]) ++touchCount;
            touchDown[slot] = true;
            touchX[slot] = x;
            touchY[slot] = y;
        }
        else
        {
            if (touchDown[slot] && touchCount > 0) --touchCount;
            touchDown[slot] = false;
        }
        return slot;
    }

    /// Índice do MENOR slot ativo (o "1º dedo"); kMaxTouches se nenhum.
    usize LeadFinger() const
    {
        for (usize i = 0; i < kMaxTouches; ++i)
            if (touchDown[i]) return i;
        return kMaxTouches;
    }

    /// Recolhe os índices dos primeiros `want` dedos ATIVOS (por ordem de
    /// slot). Devolve quantos encontrou (0..want). Uso: pinch (2 dedos).
    u8 ActiveFingers(usize* out, u8 want) const
    {
        u8 n = 0;
        for (usize i = 0; i < kMaxTouches && n < want; ++i)
            if (touchDown[i]) out[n++] = i;
        return n;
    }
};

// -------------------------------------------------------------------- window

/// Handle opaco para a janela/superfície nativa da plataforma.
struct NativeWindowHandle
{
    void*   handle = nullptr; // HWND / Display+Window / ANativeWindow*
    void*   connection = nullptr; // para X11: Display*; Windows: HINSTANCE
    u32     width  = 0;
    u32     height = 0;
    bool    valid  = false;
};

// ------------------------------------------------------------------ platform

/// Interface central de plataforma.
class IPlatform
{
public:
    virtual ~IPlatform() = default;

    /// Inicializa a plataforma. Devolve false se falhar (ex.: sem display).
    virtual bool Initialize(const PlatformDesc& desc) = 0;
    virtual void Shutdown() = 0;

    /// Nome do backend (ex.: "Headless", "SDL3", "Android").
    [[nodiscard]] virtual const char* BackendName() const = 0;
    /// Capacidades reportadas pelo backend.
    [[nodiscard]] virtual bool HasWindow() const = 0;
    [[nodiscard]] virtual bool HasVulkanSurface() const = 0;

    /// Processa mensagens do SO; devolve false quando pedem encerramento.
    virtual bool PumpEvents() = 0;

    /// Ciclo de vida atual (Android pausa/resume).
    [[nodiscard]] virtual AppLifecycle Lifecycle() const = 0;

    /// Estado de input do frame (atualizado por PumpEvents).
    [[nodiscard]] virtual const InputState& Input() const = 0;

    /// Input mutável (editor consome deltas/EndFrame; fim de frame limpa).
    [[nodiscard]] virtual InputState& MutableInput() = 0;

    /// Hook de eventos crus da plataforma (editor: ImGui_ImplSDL3_ProcessEvent).
    /// O callback devolve false para a plataforma também processar o evento.
    using RawEventHook = bool (*)(void* user, const void* sdlEvent);
    virtual void SetRawEventHook(void* /*user*/, RawEventHook /*hook*/) {}

    /// ETAPA 2 (autosave): true se a app vai para background desde a
    /// última consulta (WILL_ENTER_BACKGROUND no SDL3/Android onPause).
    /// O editor grava a cena antes de o SO poder matar o processo.
    [[nodiscard]] virtual bool ConsumeEnteringBackground() { return false; }

    /// P3 (ecrã escuro): true se a janela foi restaurada/exposta desde
    /// a última consulta (Android: voltar do selector SAF ou de
    /// minimizado entrega uma superfície NOVA). O Runtime recria a
    /// swapchain no próximo frame.
    [[nodiscard]] virtual bool ConsumeWindowRestored() { return false; }

    /// Janela nativa (para criação de VkSurfaceKHR); inválida em headless.
    [[nodiscard]] virtual NativeWindowHandle NativeWindow() const = 0;

    /// Segundos desde a inicialização da plataforma (relógio do SO).
    [[nodiscard]] virtual f64 TimeNow() const = 0;
};

/// Fábrica: cria o melhor backend disponível para o ambiente atual.
/// wantWindow=true tenta backend com janela; se indisponível e
/// allowFallbackHeadless=true, recorre ao headless (registado em diagnóstico).
std::unique_ptr<IPlatform> CreatePlatform(const PlatformDesc& desc,
                                          bool allowFallbackHeadless = true);

/// Fábrica explícita do backend headless (testes/CI).
std::unique_ptr<IPlatform> CreateHeadlessPlatform();

/// Bloco 8 (crash): pasta PRIVADA de ficheiros da APP (nunca dentro do
/// projecto — os crash reports/incidentes têm de sobreviver a trocas de
/// projecto). ÚNICA camada de plataforma para estes caminhos:
///  - Android: getExternalFilesDir(null) com fallback getFilesDir()
///    (AndroidFilesDir());
///  - Windows/Linux: $USERPROFILE|$HOME/.vygo (criada se inexistente),
///    fallback o directório corrente.
[[nodiscard]] std::string AppFilesDir();

} // namespace vygo::vp
