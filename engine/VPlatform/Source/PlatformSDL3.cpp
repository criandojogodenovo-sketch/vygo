// VYGO Engine — VPlatform/Source/PlatformSDL3.cpp
// Implementação do backend SDL3: janela, eventos, input, resize,
// ciclo de vida e superfície Vulkan. Todo o SDL vive aqui.

#include "VPlatform/PlatformSDL3.hpp"

#include "VDiagnostics/Diagnostics.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstring>
#include <cstdio>
#include <unordered_map>

#if defined(__ANDROID__)
#include <android/log.h>
#define PLAT_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#define PLAT_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "VYGO", __VA_ARGS__)
#define PLAT_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VYGO", __VA_ARGS__)
#else
#define PLAT_LOGI(...) ((void)0)
#define PLAT_LOGW(...) ((void)0)
#define PLAT_LOGE(...) ((void)0)
#endif

namespace vygo::vp
{

namespace
{

vd::DiagnosticsHub* g_sdlHub = nullptr;

/// 5B.7: registo PROCESSO-GLOBAL do backend que tem o direito de destruir
/// a janela SDL (Android: uma por processo). A propriedade TRANSFERE-SE
/// quando um 2.º backend adota a janela existente; volta a nullptr quando
/// o dono encerra. Sem isto, o criador original destruía a janela por baixo
/// do adotante (dangling) ou o adotante fechava o subsistema de outro.
class SDL3Platform;
SDL3Platform* g_windowOwner = nullptr;

/// Nome do chamador para avisos de idempotência: usa a app declarada no
/// desc (o appName chega do editor/runtime) e o PC de retorno como
/// identificador único resolvível (addr2line) a partir do logcat.
std::string CallerName(const PlatformDesc& desc)
{
    if (!desc.appName.empty()) return desc.appName;
    if (!desc.windowTitle.empty()) return desc.windowTitle;
    return "(sem nome)";
}

/// Endereço em formato 0x… (para addr2line com o .so do dispositivo).
std::string PcString(const void* pc)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%p", pc);
    return buf;
}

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
        // 5B.7 (VRT-002): Initialize é IDEMPOTENTE. A janela SDL em Android é
        // um recurso único do processo ("Android only supports one window");
        // uma segunda chamada recriaria SDL_Init/SDL_CreateWindow e em Android
        // o 2.º SDL_CreateWindow falha sempre. Se já há janela, reutiliza-a e
        // regista um aviso com o chamador (PC resolvível via addr2line).
        if (m_initialized)
        {
            // M7 FIX J: _ReturnAddress() é o equivalente MSVC de
            // __builtin_return_address(0) (erro C3861 na CI Windows M6).
#if defined(_MSC_VER)
            const void* callerPC = _ReturnAddress();
#else
            const void* callerPC = __builtin_return_address(0);
#endif
            const std::string caller = CallerName(desc);
            PLAT_LOGW("SDL3: Initialize() repetida por '%s' (chamador=%p) — janela id=%u reutilizada",
                      caller.c_str(), callerPC, m_windowId);
            if (g_sdlHub)
                g_sdlHub->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Platform, 9),
                                 "Initialize() repetida por '" + caller +
                                 "' (chamador=" + PcString(callerPC) +
                                 ") — janela id=" + std::to_string(m_windowId) +
                                 " reutilizada (idempotente)",
                                 VYGO_SRC());
            m_desc = desc; // re-aplica preferências (a janela permanece a 1.ª)
            return true;
        }

        m_desc = desc;

        if (desc.wantWindow && !InitWindow(desc)) return false;

        m_initialized = true;
        m_lifecycle = AppLifecycle::Running;
        return true;
    }

    void Shutdown() override
    {
        if (!m_initialized && m_window == nullptr && !m_sdlOwned)
            return; // 5B.7: idempotente (destrutor pode chamar de novo)

        // superfície é destruída pelo VRenderer (dono do VkInstance)
        if (m_window)
        {
            // 5B.7: regra única — destrói a janela quem for o DONO registado.
            // O criador original transfere a propriedade ao ser adotado por
            // outro backend; quem fica dono destrói no SEU shutdown. Nunca
            // contamos com o SDL_QuitSubSystem para destruir janelas à socapa.
            if (g_windowOwner == this)
            {
                SDL_DestroyWindow(m_window);
                PLAT_LOGI("SDL3: janela id=%u destruida no shutdown (dono)", m_windowId);
                g_windowOwner = nullptr;
            }
            else
            {
                PLAT_LOGI("SDL3: janela id=%u nao e' nossa (dono=%p) — deixada intacta",
                          m_windowId, (void*)g_windowOwner);
            }
            m_window = nullptr;
            m_windowId = 0;
        }
        if (m_sdlOwned)
        {
            // 5B.7: devolver apenas o subsistema que pedimos (VIDEO). O SDL_Quit()
            // global de antes derrubava TODO o SDL do processo — em Android
            // incluía o subsistema de activity do SDL_main, partindo o arranque
            // de uma Activity reaberta no mesmo processo.
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            m_sdlOwned = false;
        }
        m_initialized = false;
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
                    // P3 (ecrã escuro): ao voltar do selector SAF ou de
                    // minimizado, o Android entrega uma superfície NOVA
                    // (ANativeWindow recriado). A swapchain antiga fica
                    // órfã e o próximo acquire falha em silêncio => ecrã
                    // PRETO. Sinalizamos o Runtime (ConsumeWindowRestored)
                    // para recriar a swapchain no próximo frame.
                    m_lifecycle = AppLifecycle::Running;
                    m_windowRestored = true;
                    PLAT_LOGI("P3: janela restaurada/exposta — "
                              "swapchain a recriar (sinal ao Runtime)");
                    break;

                // ETAPA 2 (autosave): o SO vai mandar a app para o
                // background (Android: onPause pelo SDLActivity; iOS/
                // desktop: minimizar). O editor grava ANTES de perder
                // CPU — se o SO matar o processo, a cena está no disco.
                case SDL_EVENT_WILL_ENTER_BACKGROUND:
                    m_lifecycle = AppLifecycle::Paused;
                    m_enteringBackground = true; // consumido pelo Runtime
                    break;
                case SDL_EVENT_DID_ENTER_FOREGROUND:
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

                // ---- toque (M9/A2): dedos → InputState
                // O fingerID do SO é ARBITRÁRIO (Android: ≥1 sempre —
                // SDL_androidtouch.c: "Finger ID should be greater than
                // 0"). Atribuímos slots no down e mantemos até up/cancel;
                // o mapeamento é por janela. O "1º dedo" (menor slot
                // ativo — LeadFinger()) emula o rato esquerdo: posição,
                // down/up E deltas (o rato sintético do SDL3 não traz
                // xrel/yrel e o hook do ImGui consome MOUSE_*).
                case SDL_EVENT_FINGER_DOWN:
                {
                    const SDL_FingerID fid = e.tfinger.fingerID;
                    usize slot = TouchSlotForId(m_windowId, fid);
                    if (slot == InputState::kMaxTouches)
                        slot = AcquireTouchSlot(m_windowId, fid);
                    if (slot == InputState::kMaxTouches) break; // cheio

                    int w = 0, h = 0;
                    if (m_window != nullptr) SDL_GetWindowSize(m_window, &w, &h);
                    const f32 px = e.tfinger.x * f32(w);
                    const f32 py = e.tfinger.y * f32(h);
                    const usize lead = m_input.LeadFinger();
                    m_input.SetTouch(slot, px, py, true);
                    m_input.touchDX[slot] = 0.0f; // down: sem delta
                    m_input.touchDY[slot] = 0.0f;

                    // se este dedo é o 1º (lead), o rato acompanha-o
                    if (slot == lead || m_input.LeadFinger() == slot)
                    {
                        m_input.mouseX = px;
                        m_input.mouseY = py;
                        m_input.mouseDown[static_cast<usize>(
                            MouseButton::Left)] = true;
                        m_input.mousePressed[static_cast<usize>(
                            MouseButton::Left)] = true;
                    }
                    break;
                }

                case SDL_EVENT_FINGER_MOTION:
                {
                    const SDL_FingerID fid = e.tfinger.fingerID;
                    const usize slot = TouchSlotForId(m_windowId, fid);
                    if (slot == InputState::kMaxTouches) break; // nunca viu o down

                    int w = 0, h = 0;
                    if (m_window != nullptr) SDL_GetWindowSize(m_window, &w, &h);
                    const f32 px = e.tfinger.x * f32(w);
                    const f32 py = e.tfinger.y * f32(h);
                    // delta por dedo desde o último evento (câmara/pinch)
                    m_input.touchDX[slot] = px - m_input.touchX[slot];
                    m_input.touchDY[slot] = py - m_input.touchY[slot];
                    const bool eraLead = (slot == m_input.LeadFinger());
                    m_input.SetTouch(slot, px, py, true);

                    // o lead emula o rato COM deltas (M9: antes o rato
                    // sintético trazia xrel=0 e o hook ImGui o consumia —
                    // a câmara nunca via movimento).
                    if (eraLead)
                    {
                        m_input.mouseX = px;
                        m_input.mouseY = py;
                        m_input.mouseDX += m_input.touchDX[slot];
                        m_input.mouseDY += m_input.touchDY[slot];
                        m_input.mouseDown[static_cast<usize>(
                            MouseButton::Left)] = true;
                    }
                    break;
                }

                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED: // 5B.2: cancelamento = up
                {
                    const SDL_FingerID fid = e.tfinger.fingerID;
                    const usize slot = TouchSlotForId(m_windowId, fid);
                    if (slot == InputState::kMaxTouches) break; // nunca viu o down
                    const f32 lastX = m_input.touchX[slot];
                    const f32 lastY = m_input.touchY[slot];
                    const bool eraLead = (slot == m_input.LeadFinger());
                    m_input.SetTouch(slot, lastX, lastY, false);
                    ReleaseTouchSlot(m_windowId, fid);
                    if (slot < InputState::kMaxTouches)
                    {
                        m_input.touchDX[slot] = 0.0f;
                        m_input.touchDY[slot] = 0.0f;
                    }
                    // o rato esquerdo só sobe quando NENHUM dedo fica
                    if (eraLead && m_input.LeadFinger() == InputState::kMaxTouches)
                    {
                        m_input.mouseDown[static_cast<usize>(
                            MouseButton::Left)] = false;
                    }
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

    /// ETAPA 2 (autosave): true quando a app vai para background
    /// (WILL_ENTER_BACKGROUND) desde a última consulta. O editor usa-o
    /// para gravar a cena ANTES de o SO suspender/matar o processo.
    [[nodiscard]] bool ConsumeEnteringBackground() override
    {
        const bool r = m_enteringBackground;
        m_enteringBackground = false;
        return r;
    }

    /// P3 (ecrã escuro): a janela foi restaurada/exposta — o Runtime
    /// recria a swapchain (superfície Android nova após selector/minimizar).
    [[nodiscard]] bool ConsumeWindowRestored() override
    {
        const bool r = m_windowRestored;
        m_windowRestored = false;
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
        // VYGO FIX (crash ao escolher ficheiro no SAF): ao ABRIR o
        // seletor, o Android destrói a superfície (onNativeSurface-
        // Destroyed -> ANativeWindow_release + native_window=NULL).
        // Um SURFACE_LOST do acquire levava o RecreateSurface a pedir
        // uma VkSurfaceKHR sobre esse ANativeWindow MORTO => SIGSEGV
        // dentro de libvulkan.so. Se o ciclo de vida diz que a app
        // está em pausa/fundo, a janela nativa pode não existir: NÃO
        // tentar (o guard do SDL devolveria erro; aqui evitamos logo
        // a chamada). O próximo EXPOSED/RESTORED (superfície nova)
        // volta a tentar com segurança.
        if (m_lifecycle != AppLifecycle::Running)
        {
            PLAT_LOGI("surface: app em pausa/fundo (lifecycle=%d) — "
                      "superfície não criada; espera do restauro",
                      static_cast<int>(m_lifecycle));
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
    // ------------------------------------------------ M9/A2: mapa dedo→slot
    // Até kMaxTouches dedos por janela. IDs do SO são arbitrários (Android
    // ≥1); os slots são densos e atribuídos ao primeiro livre no down.
    struct TouchMap
    {
        SDL_FingerID ids[InputState::kMaxTouches] = {};
        bool used[InputState::kMaxTouches] = {};
    };
    std::unordered_map<u32, TouchMap> m_touchMaps; // por windowID

    /// Slot do dedo (fid) nesta janela; kMaxTouches se não mapeado.
    usize TouchSlotForId(u32 windowId, SDL_FingerID fid) const
    {
        const auto it = m_touchMaps.find(windowId);
        if (it == m_touchMaps.end()) return InputState::kMaxTouches;
        const TouchMap& tm = it->second;
        for (usize i = 0; i < InputState::kMaxTouches; ++i)
            if (tm.used[i] && tm.ids[i] == fid) return i;
        return InputState::kMaxTouches;
    }

    /// Atribui slot livre ao dedo; kMaxTouches se cheio (>8 dedos).
    usize AcquireTouchSlot(u32 windowId, SDL_FingerID fid)
    {
        TouchMap& tm = m_touchMaps[windowId]; // cria se falta
        for (usize i = 0; i < InputState::kMaxTouches; ++i)
        {
            if (!tm.used[i])
            {
                tm.used[i] = true;
                tm.ids[i] = fid;
                return i;
            }
        }
        return InputState::kMaxTouches;
    }

    /// Liberta o slot do dedo (up/cancel).
    void ReleaseTouchSlot(u32 windowId, SDL_FingerID fid)
    {
        const auto it = m_touchMaps.find(windowId);
        if (it == m_touchMaps.end()) return;
        TouchMap& tm = it->second;
        for (usize i = 0; i < InputState::kMaxTouches; ++i)
            if (tm.used[i] && tm.ids[i] == fid)
            {
                tm.used[i] = false;
                return;
            }
    }

    bool InitWindow(const PlatformDesc& desc)
    {
        // 5B.7 (VRT-002): se JÁ existe uma janela SDL neste processo, não se
        // cria outra. O Android impõe uma janela por processo ("Android only
        // supports one window") e o desktop ganharia uma janela fantasma
        // vazia. Adota a existente (id + handle) e regista aviso com o chamador.
        int existingCount = 0;
        SDL_Window** existing = SDL_GetWindows(&existingCount);
        if (existing != nullptr && existingCount > 0)
        {
            m_window = existing[0]; // adotada: passa a pertencer a este backend
            m_windowId = SDL_GetWindowID(m_window);
            SDL_free(existing); // array é do chamador (libertar SEMPRE)
            m_sdlOwned = true; // assumimos também o subsistema VIDEO (Shutdown devolve-o)

            // 5B.7: o subsistema passa a ter uma referência NOSSA (o criador
            // original devolve a dele no Shutdown dele sem desligar o VIDEO
            // enquanto nós formos donos). A propriedade da JANELA transfere-se
            // para este backend: o antigo dono sai sem destruí-la.
            SDL_InitSubSystem(SDL_INIT_VIDEO); // +1 ref (adotante)
            g_windowOwner = this; // janela é nossa a partir de agora

            const std::string caller = CallerName(desc);
            // M7 FIX J: equivalente MSVC (CI Windows M6: C3861)
#if defined(_MSC_VER)
            const void* callerPC = _ReturnAddress();
#else
            const void* callerPC = __builtin_return_address(0);
#endif
            int pw = 0, ph = 0;
            SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
            PLAT_LOGW("SDL3: '%s' pediu uma 2.a janela (chamador=%s); a existente (id=%u, %dx%d) e' adotada/reutilizada",
                      caller.c_str(), PcString(callerPC).c_str(), m_windowId, pw, ph);
            if (g_sdlHub)
                g_sdlHub->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Platform, 9),
                                 "janela SDL ja existente (id=" + std::to_string(m_windowId) +
                                 ", " + std::to_string(pw) + "x" + std::to_string(ph) +
                                 ") — adotada por '" + caller + "' (chamador=" +
                                 PcString(callerPC) +
                                 ") em vez de criar a 2.a (Android: uma janela por processo)",
                                 VYGO_SRC());
            m_desc = desc;
            return true;
        }
        if (existing != nullptr) SDL_free(existing);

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

#if defined(__ANDROID__)
        // T2: a app é LANDSCAPE por definição (M9/A1 sensorLandscape).
        // Este hint diz ao SDL3 (ANTES da janela — é lido no create da
        // surface Android) para recusar orientations portrait: a app
        // abre direto na horizontal e o sistema nunca a propõe vertical,
        // mesmo que o manifest seja ignorado por OEM/launcher.
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        PLAT_LOGI("SDL_HINT_ORIENTATIONS=LandscapeLeft LandscapeRight");
#endif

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
            // 5B.7: NÃO chamar SDL_Quit() aqui. Este caminho só corre na
            // PRIMEIRA janela; um SDL_Quit derrubava também o subsistema de
            // activity (SDL_main) e partia a reabertura da Activity no mesmo
            // processo. O subsistema devolve-se no Shutdown ordenado.
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            m_sdlOwned = false;
            return false;
        }
        m_windowId = SDL_GetWindowID(m_window);
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
        PLAT_LOGI("janela criada id=%u pixels=%dx%d", m_windowId, pw, ph);
        g_windowOwner = this; // fomos nós que a criámos — somos o dono
        return true;
    }

    PlatformDesc m_desc{};
    SDL_Window*  m_window = nullptr;
    u32          m_windowId = 0;
    bool         m_sdlOwned = false;
    bool         m_initialized = false;
    AppLifecycle m_lifecycle = AppLifecycle::Uninitialized;
    InputState   m_input{};
    bool         m_quitRequested = false;
    bool         m_pendingResize = false;
    bool         m_enteringBackground = false; // ETAPA 2: autosave hook
    bool         m_windowRestored = false;     // P3: recriar swapchain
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
