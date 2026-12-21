// VYGO Engine — VPlatform/Platform.cpp
// Fábrica de plataformas + backend Headless.

#include "VPlatform/Platform.hpp"

#if defined(VYGO_PLATFORM_SDL3)
#include "VPlatform/PlatformSDL3.hpp"
#endif

#include "VDiagnostics/Diagnostics.hpp"

#include <chrono>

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
        return CreateHeadlessPlatform();
    }
    return nullptr;
}

} // namespace vygo::vp
