// VYGO Engine — VPlatform/Source/PlatformSDL3.cpp
// Implementação do backend SDL3: janela, eventos, input, resize,
// ciclo de vida e superfície Vulkan. Todo o SDL vive aqui.

#include "VPlatform/PlatformSDL3.hpp"

#include "VDiagnostics/Diagnostics.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstring>
#include <unordered_map>

#if defined(__ANDROID__)
#include <android/log.h>
#define PLAT_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#define PLAT_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VYGO", __VA_ARGS__)
#else
#define PLAT_LOGI(...) ((void)0)
#define PLAT_LOGE(...) ((void)0)
#endif

namespace vygo::vp
{

namespace
{

vd::DiagnosticsHub* g_sdlHub = nullptr;

/// Converte SDL scancode/keycode para código lógico VYGO ( mapa estável
/// documentado; scripts e gameplay usam estes códigos, nunca SDL codes).
enum class VKey : u32
{
    Unknown = 0,
    A = 4, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    N0 = 30, N1, N2, N3, N4, N5, N6, N7, N8, N9,
    Space = 40, Enter = 41, Escape = 42, Backspace = 43, Tab = 44,
    Left = 50, Right, Up, Down,
    LShift = 60, RShift, LCtrl = 62, RCtrl, LAlt = 64, RAlt,
    F1 = 70, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12
};

u32 MapSDLScancode(SDL_Scancode sc)
{
    switch (sc)
    {
        case SDL_SCANCODE_A: return static_cast<u32>(VKey::A);
        case SDL_SCANCODE_B: return static_cast<u32>(VKey::B);
        case SDL_SCANCODE_C: return static_cast<u32>(VKey::C);
        case SDL_SCANCODE_D: return static_cast<u32>(VKey::D);
        case SDL_SCANCODE_E: return static_cast<u32>(VKey::E);
        case SDL_SCANCODE_F: return static_cast<u32>(VKey::F);
        case SDL_SCANCODE_G: return static_cast<u32>(VKey::G);
        case SDL_SCANCODE_H: return static_cast<u32>(VKey::H);
        case SDL_SCANCODE_I: return static_cast<u32>(VKey::I);
        case SDL_SCANCODE_J: return static_cast<u32>(VKey::J);
        case SDL_SCANCODE_K: return static_cast<u32>(VKey::K);
        case SDL_SCANCODE_L: return static_cast<u32>(VKey::L);
        case SDL_SCANCODE_M: return static_cast<u32>(VKey::M);
        case SDL_SCANCODE_N: return static_cast<u32>(VKey::N);
        case SDL_SCANCODE_O: return static_cast<u32>(VKey::O);
        case SDL_SCANCODE_P: return static_cast<u32>(VKey::P);
        case SDL_SCANCODE_Q: return static_cast<u32>(VKey::Q);
        case SDL_SCANCODE_R: return static_cast<u32>(VKey::R);
        case SDL_SCANCODE_S: return static_cast<u32>(VKey::S);
        case SDL_SCANCODE_T: return static_cast<u32>(VKey::T);
        case SDL_SCANCODE_U: return static_cast<u32>(VKey::U);
        case SDL_SCANCODE_V: return static_cast<u32>(VKey::V);
        case SDL_SCANCODE_W: return static_cast<u32>(VKey::W);
        case SDL_SCANCODE_X: return static_cast<u32>(VKey::X);
        case SDL_SCANCODE_Y: return static_cast<u32>(VKey::Y);
        case SDL_SCANCODE_Z: return static_cast<u32>(VKey::Z);
        case SDL_SCANCODE_0: return static_cast<u32>(VKey::N0);
        case SDL_SCANCODE_1: return static_cast<u32>(VKey::N1);
        case SDL_SCANCODE_2: return static_cast<u32>(VKey::N2);
        case SDL_SCANCODE_3: return static_cast<u32>(VKey::N3);
        case SDL_SCANCODE_4: return static_cast<u32>(VKey::N4);
        case SDL_SCANCODE_5: return static_cast<u32>(VKey::N5);
        case SDL_SCANCODE_6: return static_cast<u32>(VKey::N6);
        case SDL_SCANCODE_7: return static_cast<u32>(VKey::N7);
        case SDL_SCANCODE_8: return static_cast<u32>(VKey::N8);
        case SDL_SCANCODE_9: return static_cast<u32>(VKey::N9);
        case SDL_SCANCODE_SPACE: return static_cast<u32>(VKey::Space);
        case SDL_SCANCODE_RETURN: return static_cast<u32>(VKey::Enter);
        case SDL_SCANCODE_ESCAPE: return static_cast<u32>(VKey::Escape);
        case SDL_SCANCODE_BACKSPACE: return static_cast<u32>(VKey::Backspace);
        case SDL_SCANCODE_TAB: return static_cast<u32>(VKey::Tab);
        case SDL_SCANCODE_LEFT: return static_cast<u32>(VKey::Left);
        case SDL_SCANCODE_RIGHT: return static_cast<u32>(VKey::Right);
        case SDL_SCANCODE_UP: return static_cast<u32>(VKey::Up);
        case SDL_SCANCODE_DOWN: return static_cast<u32>(VKey::Down);
        case SDL_SCANCODE_LSHIFT: return static_cast<u32>(VKey::LShift);
        case SDL_SCANCODE_RSHIFT: return static_cast<u32>(VKey::RShift);
        case SDL_SCANCODE_LCTRL: return static_cast<u32>(VKey::LCtrl);
        case SDL_SCANCODE_RCTRL: return static_cast<u32>(VKey::RCtrl);
        case SDL_SCANCODE_LALT: return static_cast<u32>(VKey::LAlt);
        case SDL_SCANCODE_RALT: return static_cast<u32>(VKey::RAlt);
        case SDL_SCANCODE_F1: return static_cast<u32>(VKey::F1);
        case SDL_SCANCODE_F2: return static_cast<u32>(VKey::F2);
        case SDL_SCANCODE_F3: return static_cast<u32>(VKey::F3);
        case SDL_SCANCODE_F4: return static_cast<u32>(VKey::F4);
        case SDL_SCANCODE_F5: return static_cast<u32>(VKey::F5);
        case SDL_SCANCODE_F6: return static_cast<u32>(VKey::F6);
        case SDL_SCANCODE_F7: return static_cast<u32>(VKey::F7);
        case SDL_SCANCODE_F8: return static_cast<u32>(VKey::F8);
        case SDL_SCANCODE_F9: return static_cast<u32>(VKey::F9);
        case SDL_SCANCODE_F10: return static_cast<u32>(VKey::F10);
        case SDL_SCANCODE_F11: return static_cast<u32>(VKey::F11);
        case SDL_SCANCODE_F12: return static_cast<u32>(VKey::F12);
        default: return static_cast<u32>(VKey::Unknown);
    }
}

MouseButton MapSDLButton(u8 button)
{
    switch (button)
    {
        case 1: return MouseButton::Left;
        case 2: return MouseButton::Middle;
        case 3: return MouseButton::Right;
        default: return MouseButton::Left;
    }
}

class SDL3Platform final : public IPlatform, public ISDL3Surface
{
public:
    ~SDL3Platform() override { Shutdown(); }

    bool Initialize(const PlatformDesc& desc) override
    {
        m_desc = desc;

        if (desc.wantWindow && !InitWindow(desc)) return false;

        m_lifecycle = AppLifecycle::Running;
        return true;
    }

    void Shutdown() override
    {
        // superfície é destruída pelo VRenderer (dono do VkInstance)
        if (m_window)
        {
            SDL_DestroyWindow(m_window);
            m_window = nullptr;
        }
        if (m_sdlOwned)
        {
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            SDL_Quit();
            m_sdlOwned = false;
        }
        m_lifecycle = AppLifecycle::Terminated;
    }

    [[nodiscard]] const char* BackendName() const override { return "SDL3"; }
    [[nodiscard]] bool HasWindow() const override { return m_window != nullptr; }
    [[nodiscard]] bool HasVulkanSurface() const override { return m_window != nullptr; }

    bool PumpEvents() override
    {
        SDL_Event e;
        while (SDL_PollEvent(&e))
        {
            // hook cru (editor/ImGui) — se consumir, não processamos
            if (m_rawEventHook != nullptr && m_rawEventHook(m_rawEventUser, &e))
                continue;

            switch (e.type)
            {
                case SDL_EVENT_QUIT:
                    m_quitRequested = true;
                    break;

                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    if (e.window.windowID == m_windowId) m_quitRequested = true;
                    break;

                case SDL_EVENT_WINDOW_RESIZED:
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    m_pendingResize = true;
                    break;

                case SDL_EVENT_WINDOW_MINIMIZED:
                    m_lifecycle = AppLifecycle::Paused;
                    break;
                case SDL_EVENT_WINDOW_RESTORED:
                case SDL_EVENT_WINDOW_EXPOSED:
                    m_lifecycle = AppLifecycle::Running;
                    break;

                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    m_lifecycle = AppLifecycle::Paused;
                    break;
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                    m_lifecycle = AppLifecycle::Running;
                    break;

                case SDL_EVENT_KEY_DOWN:
                case SDL_EVENT_KEY_UP:
                {
                    const u32 code = MapSDLScancode(e.key.scancode);
                    if (code != static_cast<u32>(VKey::Unknown))
                    {
                        const bool down = (e.type == SDL_EVENT_KEY_DOWN);
                        m_input.keyDown[code] = down;
                        if (down) m_input.keyPressed[code] = true;
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_MOTION:
                    m_input.mouseDX += e.motion.xrel;
                    m_input.mouseDY += e.motion.yrel;
                    m_input.mouseX = e.motion.x;
                    m_input.mouseY = e.motion.y;
                    break;

                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_UP:
                {
                    const MouseButton b = MapSDLButton(e.button.button);
                    const bool down = (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                    m_input.mouseDown[static_cast<usize>(b)] = down;
                    if (down) m_input.mousePressed[static_cast<usize>(b)] = true;
                    break;
                }

                case SDL_EVENT_MOUSE_WHEEL:
                    m_input.wheelDelta += e.wheel.y;
                    break;

                // ---- toque (5B): dedos → InputState (VYGO.Input + editor)
                case SDL_EVENT_FINGER_DOWN:
                case SDL_EVENT_FINGER_MOTION:
                {
                    const usize finger = static_cast<usize>(e.tfinger.fingerID);
                    // tfinger x,y são normalizados [0..1] no touch;
                    // converter para pixels da janela
                    int w = 0, h = 0;
                    if (m_window != nullptr)
                        SDL_GetWindowSize(m_window, &w, &h);
                    const f32 px = e.tfinger.x * f32(w);
                    const f32 py = e.tfinger.y * f32(h);
                    m_input.SetTouch(finger, px, py, true);
                    // 1º dedo = esquerdo do rato (gizmos/seleção usam isto)
                    if (finger == 0)
                    {
                        m_input.mouseX = px;
                        m_input.mouseY = py;
                        m_input.mouseDown[static_cast<usize>(MouseButton::Left)] = true;
                        m_input.mousePressed[static_cast<usize>(MouseButton::Left)] =
                            (e.type == SDL_EVENT_FINGER_DOWN);
                    }
                    break;
                }

                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED: // 5B.2: cancelamento = UP
                {
                    // 5B.2: fingerID e opaco (Android: >=1 e arbitrario) —
                    // NUNCA indexar arrays sem guardar (era OOB -> SIGSEGV).
                    const usize finger = static_cast<usize>(e.tfinger.fingerID);
                    if (finger >= decltype(m_input)::kMaxTouches)
                    {
                        // fora dos limites: so limpar via SetTouch (ignora);
                        // nao ha estado valido para este id
                        break;
                    }
                    m_input.SetTouch(finger, m_input.touchX[finger],
                                     m_input.touchY[finger], false);
                    if (finger == 0)
                        m_input.mouseDown[static_cast<usize>(MouseButton::Left)] = false;
                    break;
                }

                default: break;
            }
        }
        return !m_quitRequested;
    }

    [[nodiscard]] AppLifecycle Lifecycle() const override { return m_lifecycle; }
    [[nodiscard]] const InputState& Input() const override { return m_input; }
    [[nodiscard]] InputState& MutableInput() override { return m_input; }

    [[nodiscard]] NativeWindowHandle NativeWindow() const override
    {
        NativeWindowHandle h;
        h.handle = m_window; // SDL_Window* opaco; superfície via SDL_Vulkan_CreateSurface
        if (m_window)
        {
            int w = 0, hgt = 0;
            SDL_GetWindowSizeInPixels(m_window, &w, &hgt);
            h.width  = static_cast<u32>(w > 0 ? w : 0);
            h.height = static_cast<u32>(hgt > 0 ? hgt : 0);
            h.valid  = true;
        }
        return h;
    }

    [[nodiscard]] f64 TimeNow() const override
    {
        return static_cast<f64>(SDL_GetTicksNS()) / 1e9;
    }

    // ------------------------------------------------ extensões SDL3-only

    /// Roda de rato acumulada no frame (zoom).
    /// Roda de rato acumulada no frame (zoom) — espelha InputState.wheelDelta.
    [[nodiscard]] f32 ConsumeWheel() { return m_input.wheelDelta; }

    /// true se houve resize desde a última consulta (swapchain recria).
    bool ConsumeResize()
    {
        const bool r = m_pendingResize;
        m_pendingResize = false;
        return r;
    }

    // ---- ISDL3Surface (superfície Vulkan) ----

    [[nodiscard]] std::vector<const char*> VulkanInstanceExtensions() const override
    {
        u32 count = 0;
        const char* const* exts = SDL_Vulkan_GetInstanceExtensions(&count);
        return std::vector<const char*>(exts, exts + count);
    }

    bool CreateVulkanSurface(VkInstance instance, VkSurfaceKHR* outSurface) const override
    {
        if (m_window == nullptr || instance == VK_NULL_HANDLE)
        {
            PLAT_LOGE("surface: janela/instancia nula");
            return false;
        }
        const bool ok = SDL_Vulkan_CreateSurface(m_window, instance, nullptr, outSurface);
        if (!ok)
        {
            PLAT_LOGE("SDL_Vulkan_CreateSurface falhou: %s",
                      SDL_GetError() ? SDL_GetError() : "(sem mensagem SDL)");
        }
        else
        {
            PLAT_LOGI("superficie Vulkan SDL3 criada");
        }
        return ok;
    }

    /// Bloqueia/oculta o cursor (modo órbita do editor).
    void SetRelativeMouse(bool enabled)
    {
        if (m_window) SDL_SetWindowRelativeMouseMode(m_window, enabled);
    }

    void SetRawEventHook(void* user, RawEventHook hook) override
    {
        m_rawEventUser = user;
        m_rawEventHook = hook;
    }

private:
    bool InitWindow(const PlatformDesc& desc)
    {
        PLAT_LOGI("plataforma: SDL_Init(SDL_INIT_VIDEO)");
        if (!SDL_Init(SDL_INIT_VIDEO))
        {
            const char* err = SDL_GetError() ? SDL_GetError() : "(sem mensagem)";
            PLAT_LOGE("SDL_Init(SDL_INIT_VIDEO) falhou: %s", err);
            if (g_sdlHub)
                g_sdlHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Platform, 10),
                                 std::string("SDL_Init falhou: ") + err);
            return false;
        }
        m_sdlOwned = true;
        PLAT_LOGI("SDL_INIT_VIDEO ok");

        PLAT_LOGI("SDL_CreateWindow '%s' %ux%u (VULKAN|RESIZABLE)",
                  desc.windowTitle.c_str(), desc.windowWidth, desc.windowHeight);
        m_window = SDL_CreateWindow(desc.windowTitle.c_str(),
                                    desc.windowWidth, desc.windowHeight,
                                    SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
        if (m_window == nullptr)
        {
            const char* err = SDL_GetError() ? SDL_GetError() : "(sem mensagem)";
            PLAT_LOGE("SDL_CreateWindow falhou: %s", err);
            if (g_sdlHub)
                g_sdlHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Platform, 11),
                                 std::string("SDL_CreateWindow falhou: ") + err);
            SDL_Quit();
            m_sdlOwned = false;
            return false;
        }
        m_windowId = SDL_GetWindowID(m_window);
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
        PLAT_LOGI("janela criada id=%u pixels=%dx%d", m_windowId, pw, ph);
        return true;
    }

    PlatformDesc m_desc{};
    SDL_Window*  m_window = nullptr;
    u32          m_windowId = 0;
    bool         m_sdlOwned = false;
    AppLifecycle m_lifecycle = AppLifecycle::Uninitialized;
    InputState   m_input{};
    bool         m_quitRequested = false;
    bool         m_pendingResize = false;
    void*        m_rawEventUser = nullptr;
    RawEventHook m_rawEventHook = nullptr;
};

} // namespace

std::unique_ptr<IPlatform> CreateSDL3Platform()
{
    return std::make_unique<SDL3Platform>();
}

ISDL3Surface* AsSDL3Surface(IPlatform* platform)
{
    return dynamic_cast<ISDL3Surface*>(platform);
}

void SetSDL3Diagnostics(vd::DiagnosticsHub* hub)
{
    g_sdlHub = hub;
}

} // namespace vygo::vp
