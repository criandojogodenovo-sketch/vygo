// VYGO Engine — VRenderer/Renderer.hpp
// Inicialização Vulkan: instância, seleção de dispositivo físico,
// dispositivo lógico e filas. Sem fingimento: o estado reportado reflete
// exatamente o que foi inicializado (sem ICD => sem dispositivo; sem
// superfície => sem swapchain).

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <string>
#include <vector>

#include <volk.h>

namespace vygo::vr
{

/// Estado exato do renderer Vulkan.
enum class RendererState : u8
{
    Uninitialized = 0, // nada criado
    LoaderReady,       // volk carregou o loader Vulkan
    InstanceReady,     // VkInstance criada
    DeviceReady,       // dispositivo físico + lógico + filas prontos
    SurfaceReady,      // VkSurfaceKHR criada (requer janela)
    Failed             // erro irrecuperável no último passo
};

/// Configuração do renderer.
struct RendererDesc
{
    std::string appName   = "VYGO";
    std::string engineName = "VYGO Engine";
    u32 appVersion    = VK_MAKE_VERSION(0, 1, 0);
    u32 engineVersion = VK_MAKE_VERSION(0, 1, 0);
    bool enableValidation = true;  // usa camadas se disponíveis (não falha sem elas)
    bool requireDiscreteGPU = false; // preferir, não exigir
    /// Extensões de instância extra (ex.: superfície pedida pela plataforma).
    std::vector<const char*> requiredInstanceExtensions;
    /// FASE1/F2: render SEM swapchain (target offscreen próprio). Usado
    /// por callers sem display real (testes com ICD lavapipe: swapchain
    /// no driver offscreen da SDL deadlocka no present).
    bool offscreen = false;
    u32  offscreenWidth = 256;
    u32  offscreenHeight = 256;
};

/// Informação do dispositivo físico escolhido (para diagnóstico/editor).
struct PhysicalDeviceInfo
{
    VkPhysicalDevice            handle = VK_NULL_HANDLE;
    std::string                 name;
    VkPhysicalDeviceType        type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
    u32                         apiVersion = 0;
    u32                         driverVersion = 0;
    VkDeviceSize                deviceLocalMemory = 0; // heaps LOCAL (VRAM ou partição)
    u32                         graphicsQueueFamily = VK_QUEUE_FAMILY_IGNORED;
    u32                         presentQueueFamily  = VK_QUEUE_FAMILY_IGNORED; // requer superfície
    bool                        supportsGeometryShader = false;
};

/// Estatísticas do processo de inicialização (transparência total).
struct InitTrace
{
    u32 loadersFound        = 0;
    u32 physicalDevicesFound = 0;
    u32 validationLayersActive = 0;
    u32 extensionCount = 0;
    std::vector<std::string> notes; // observações do processo (ex.: "sem ICD")
};

/// Contexto Vulkan do renderer. Move-only, RAII.
class RendererContext
{
public:
    RendererContext() = default;
    ~RendererContext() { Shutdown(); }

    VYGO_NON_COPYABLE(RendererContext);
    VYGO_MOVABLE(RendererContext); // atenção: VkInstance não é refcounted; mover invalida a origem

    /// Inicializa até onde o ambiente permitir. Devolve o estado atingido.
    /// Cada transição é registada no hub de diagnóstico.
    RendererState Initialize(const RendererDesc& desc);

    /// Encerra na ordem inversa (device → instance → loader).
    void Shutdown();

    [[nodiscard]] RendererState State() const { return m_state; }
    [[nodiscard]] bool IsDeviceReady() const { return m_state == RendererState::DeviceReady || m_state == RendererState::SurfaceReady; }
    [[nodiscard]] const PhysicalDeviceInfo& PhysicalDevice() const { return m_physical; }
    [[nodiscard]] const InitTrace& Trace() const { return m_trace; }

    [[nodiscard]] VkInstance Instance() const { return m_instance; }
    [[nodiscard]] VkDevice   Device() const { return m_device; }
    /// Fila gráfica (válida quando DeviceReady).
    [[nodiscard]] VkQueue    GraphicsQueue() const { return m_graphicsQueue; }
    [[nodiscard]] u32        GraphicsQueueFamily() const { return m_physical.graphicsQueueFamily; }

    /// Resumo textual do estado (para arranque e testes).
    [[nodiscard]] std::string DescribeState() const;

private:
    RendererState     m_state = RendererState::Uninitialized;
    RendererDesc      m_desc{};
    PhysicalDeviceInfo m_physical{};
    InitTrace         m_trace{};
    VkInstance        m_instance = VK_NULL_HANDLE;
    VkDevice          m_device = VK_NULL_HANDLE;
    VkQueue           m_graphicsQueue = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_debugMessenger = VK_NULL_HANDLE;

    bool CreateInstance();
    bool PickPhysicalDevice();
    bool CreateLogicalDevice();
};

/// Utilitário: converte VkResult para texto legível.
[[nodiscard]] const char* VkResultToString(VkResult r) noexcept;

/// Injeta o hub de diagnóstico usado pelo renderer (chamar antes de Initialize).
void SetDiagnostics(vd::DiagnosticsHub* hub);

} // namespace vygo::vr
