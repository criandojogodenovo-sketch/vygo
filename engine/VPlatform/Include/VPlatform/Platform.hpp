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
    static constexpr usize kMaxTouches = 8;
    u8    touchCount = 0;
    f32   touchX[kMaxTouches] = {};
    f32   touchY[kMaxTouches] = {};
    bool  touchDown[kMaxTouches] = {};

    void EndFrame() // limpa transições "pressed"
    {
        for (auto& p : keyPressed) p = false;
        for (auto& p : mousePressed) p = false;
        mouseDX = mouseDY = 0.0f;
        wheelDelta = 0.0f;
    }

    /// Regista/atualiza um dedo (id estável 0..7); move conta como down.
    void SetTouch(usize finger, f32 x, f32 y, bool down)
    {
        if (finger >= kMaxTouches) return;
        if (down)
        {
            if (touchCount <= finger) touchCount = static_cast<u8>(finger + 1);
            touchX[finger] = x;
            touchY[finger] = y;
            touchDown[finger] = true;
        }
        else if (finger < touchCount)
        {
            touchDown[finger] = false;
            // comprimir: remover buracos no fim
            while (touchCount > 0 && !touchDown[touchCount - 1])
                --touchCount;
        }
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

} // namespace vygo::vp
