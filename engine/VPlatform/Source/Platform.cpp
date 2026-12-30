// VYGO Engine — VPlatform/Platform.cpp
// Fábrica de plataformas + backend Headless.

#include "VPlatform/Platform.hpp"

#if defined(VYGO_PLATFORM_SDL3)
#include "VPlatform/PlatformSDL3.hpp"
#endif

#if defined(__ANDROID__)
#include "VPlatform/PlatformAndroid.hpp"
#endif

#include "VDiagnostics/Diagnostics.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace vygo::vp
{

// ---------------------------------------------------------------- headless

namespace
{

class HeadlessPlatform final : public IPlatform
{
public:
    bool Initialize(const PlatformDesc& desc) override
    {
        m_desc = desc;
        m_start = std::chrono::steady_clock::now();
        m_lifecycle = AppLifecycle::Running;
        return true;
    }

    void Shutdown() override
    {
        m_lifecycle = AppLifecycle::Terminated;
    }

    [[nodiscard]] const char* BackendName() const override { return "Headless"; }
    [[nodiscard]] bool HasWindow() const override { return false; }
    [[nodiscard]] bool HasVulkanSurface() const override { return false; }

    bool PumpEvents() override
    {
        // sem SO de janelas: apenas respeita pedido de quit injetado (testes)
        return !m_quitRequested;
    }

    [[nodiscard]] AppLifecycle Lifecycle() const override { return m_lifecycle; }
    [[nodiscard]] const InputState& Input() const override { return m_input; }
    [[nodiscard]] InputState& MutableInput() override { return m_input; }

    [[nodiscard]] NativeWindowHandle NativeWindow() const override { return {}; }

    [[nodiscard]] f64 TimeNow() const override
    {
        auto d = std::chrono::steady_clock::now() - m_start;
        return std::chrono::duration_cast<std::chrono::nanoseconds>(d).count() / 1e9;
    }

    // extensões de teste (não fazem parte de IPlatform)
    void TestRequestQuit() { m_quitRequested = true; }
    void TestInjectKey(u32 code, KeyAction action)
    {
        if (action == KeyAction::Down)
        {
            m_input.keyDown[code & 255] = true;
            m_input.keyPressed[code & 255] = true;
        }
        else m_input.keyDown[code & 255] = false;
    }

private:
    PlatformDesc m_desc{};
    AppLifecycle m_lifecycle = AppLifecycle::Uninitialized;
    InputState   m_input{};
    bool         m_quitRequested = false;
    std::chrono::steady_clock::time_point m_start{};
};

} // namespace

// ------------------------------------------------------------------ fábrica

std::unique_ptr<IPlatform> CreateHeadlessPlatform()
{
    return std::make_unique<HeadlessPlatform>();
}

std::unique_ptr<IPlatform> CreatePlatform(const PlatformDesc& desc, bool allowFallbackHeadless)
{
#if defined(VYGO_PLATFORM_SDL3)
    if (desc.wantWindow)
    {
        // 5B.7 (VRT-002): a fábrica devolve o backend JÁ INICIALIZADO. Nunca
        // chamar Initialize() aqui de novo no chamador: a segunda chamada
        // recriava SDL_Init/SDL_CreateWindow e em Android o 2.º
        // SDL_CreateWindow falha ("Android only supports one window").
        auto p = CreateSDL3Platform();
        if (p && p->Initialize(desc)) return p;
        // falha (sem display, etc.) registada via diagnóstico pelo backend
        p.reset();
    }
#else
    (void)desc;
#endif

    if (allowFallbackHeadless)
    {
        // 5B.7: mesmo contrato do backend SDL3 — devolver JÁ INICIALIZADO
        // (lifecycle Running, relógio arrancado). Sem isto, o Runtime ficava
        // responsável por uma segunda Initialize (a fonte do VRT-002).
        auto h = CreateHeadlessPlatform();
        if (h && h->Initialize(desc)) return h;
        h.reset();
    }
    return nullptr;
}

// --------------------------------------------------- pasta da app (b8)

std::string AppFilesDir()
{
#if defined(__ANDROID__)
    // AndroidFilesDir(): getExternalFilesDir(null) -> getFilesDir() ->
    // /data/data/<pkg>/files (implementado em runtime/android/
    // vygo_android_jni.cpp; resolvido no link do alvo vygo-editor).
    std::string dir = AndroidFilesDir();
    if (!dir.empty()) return dir;
    return std::string("/data/data/com.vygo.engine/files");
#else
    // desktop: perfil do utilizador; sem HOME (serviço/sandbox) usa o CWD
    const char* home = std::getenv("USERPROFILE"); // Windows
    if (home == nullptr || *home == '\0') home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') return std::string(".");
    std::error_code ec;
    const std::string dir = std::string(home) + "/.vygo";
    std::filesystem::create_directories(dir, ec);
    return dir;
#endif
}

} // namespace vygo::vp
