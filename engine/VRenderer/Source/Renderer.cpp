// VYGO Engine — VRenderer/Renderer.cpp
// Implementação da inicialização Vulkan (volk + headers vindores em third_party).

#include "VRenderer/Renderer.hpp"

#include "VDiagnostics/Diagnostics.hpp"

#include <algorithm>
#include <cstring>
#include <set>

#if defined(__ANDROID__)
#include <android/log.h>
#define VR_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#define VR_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VYGO", __VA_ARGS__)
#else
#define VR_LOGI(...) ((void)0)
#define VR_LOGE(...) ((void)0)
#endif

namespace vygo::vr
{

namespace
{

// ------------------------------------------------- utilitários locais

vd::DiagnosticsHub* g_hub = nullptr; // injetado por Initialize (via SetDiagnostics)

/// Callback de validação Vulkan (VK_EXT_debug_utils).
VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*types*/,
    const VkDebugUtilsMessengerCallbackDataEXT* data,
    void* /*userData*/)
{
    if (g_hub == nullptr) return VK_FALSE;

    vd::Severity sev = vd::Severity::Info;
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
        sev = vd::Severity::Error;
    else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
        sev = vd::Severity::Warning;

    g_hub->Report(sev, VYGO_DIAG_CODE(Renderer, 900),
                  std::string("validacao Vulkan: ") + (data->pMessage ? data->pMessage : ""));
    return VK_FALSE; // nunca abortar a chamada Vulkan
}

[[maybe_unused]] bool HasExtension(const char* const* list, u32 count, const char* name)
{
    for (u32 i = 0; i < count; ++i)
        if (std::strcmp(list[i], name) == 0) return true;
    return false;
}

/// Pontuação de dispositivo: escolhe o mais adequado (discreta > integrada).
u32 ScoreDevice(const PhysicalDeviceInfo& info, bool preferDiscrete)
{
    u32 score = 0;
    switch (info.type)
    {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   score += 1000; break;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: score += 500;  break;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    score += 250;  break;
        default: break;
    }
    // memória local: +1 por GB (limitado para não dominar a pontuação)
    score += static_cast<u32>(std::min<u64>(info.deviceLocalMemory >> 30, 64));
    if (preferDiscrete && info.type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
        score += 2000;
    return score;
}

} // namespace

// ------------------------------------------------------------- helpers públicos

const char* VkResultToString(VkResult r) noexcept
{
    switch (r)
    {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_INCOMPLETE: return "VK_INCOMPLETE";
        case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
        default: return "VK_ERROR_(desconhecido)";
    }
}

// ------------------------------------------------------------- initialization

RendererState RendererContext::Initialize(const RendererDesc& desc)
{
    Shutdown(); // começo limpo
    m_desc = desc;
    // g_hub é injetado via SetDiagnostics() pelo Runtime ANTES de Initialize;
    // nunca o limpamos aqui (2º renderer perdia o diagnóstico — bug M1).

    // ---- passo 1: loader --------------------------------------------------
    VkResult r = volkInitialize();
    if (r != VK_SUCCESS)
    {
        m_trace.notes.push_back(std::string("volkInitialize falhou: ") + VkResultToString(r));
        VR_LOGE("volkInitialize falhou VkResult=%d (%s)",
                static_cast<int>(r), VkResultToString(r));
        m_state = RendererState::Failed;
        return m_state;
    }
    m_trace.loadersFound = 1;
    VR_LOGI("volkInitialize ok (VkResult=%d)", static_cast<int>(r));
    m_state = RendererState::LoaderReady;

    // ---- passo 2: instância ----------------------------------------------
    if (!CreateInstance())
    {
        m_state = RendererState::Failed;
        return m_state;
    }
    m_state = RendererState::InstanceReady;

    // ---- passo 3: dispositivo físico -------------------------------------
    if (!PickPhysicalDevice())
    {
        // instância fica pronta, mas sem dispositivo: estado honesto
        return m_state; // InstanceReady
    }

    // ---- passo 4: dispositivo lógico + filas ------------------------------
    if (!CreateLogicalDevice())
    {
        m_state = RendererState::Failed;
        return m_state;
    }
    m_state = RendererState::DeviceReady;
    return m_state;
}

void RendererContext::Shutdown()
{
    if (m_device != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(m_device);
        vkDestroyDevice(m_device, nullptr);
        m_device = VK_NULL_HANDLE;
    }
    if (m_debugMessenger != VK_NULL_HANDLE)
    {
        // só destruir se a instância ainda existe
        if (m_instance != VK_NULL_HANDLE)
            vkDestroyDebugUtilsMessengerEXT(m_instance, m_debugMessenger, nullptr);
        m_debugMessenger = VK_NULL_HANDLE;
    }
    if (m_instance != VK_NULL_HANDLE)
    {
        vkDestroyInstance(m_instance, nullptr);
        m_instance = VK_NULL_HANDLE;
    }
    m_graphicsQueue = VK_NULL_HANDLE;
    m_state = RendererState::Uninitialized;
    m_physical = PhysicalDeviceInfo{};
    m_trace = InitTrace{};
}

// ------------------------------------------------------------ private: instance

bool RendererContext::CreateInstance()
{
    // extensões disponíveis
    u32 extCount = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
    std::vector<VkExtensionProperties> exts(extCount);
    if (extCount > 0)
        vkEnumerateInstanceExtensionProperties(nullptr, &extCount, exts.data());
    m_trace.extensionCount = extCount;

    // camadas de validação
    u32 layerCount = 0;
    vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
    std::vector<VkLayerProperties> layers(layerCount);
    if (layerCount > 0)
        vkEnumerateInstanceLayerProperties(&layerCount, layers.data());

    std::vector<const char*> activeLayers;
    const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";
    if (m_desc.enableValidation)
    {
        bool found = false;
        for (const auto& l : layers)
            if (std::strcmp(l.layerName, kValidationLayer) == 0) { found = true; break; }
        if (found) activeLayers.push_back(kValidationLayer);
        else m_trace.notes.push_back("camada de validacao indisponivel (seguir sem ela)");
    }

    std::vector<const char*> extensions;
    bool debugUtils = false;
    for (const auto& e : exts)
        if (std::strcmp(e.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0)
        {
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            debugUtils = true;
            break;
        }

    // extensões pedidas pela plataforma (superfície) — validar disponibilidade
    for (const char* req : m_desc.requiredInstanceExtensions)
    {
        const bool available = std::any_of(
            exts.begin(), exts.end(),
            [&](const VkExtensionProperties& e)
            { return std::strcmp(e.extensionName, req) == 0; });
        if (!available)
        {
            m_trace.notes.push_back(std::string("extensao de instancia indisponivel: ") + req);
            continue; // não incluir; a criação da superfície falhará com diagnóstico claro
        }
        extensions.push_back(req);
    }

    VkApplicationInfo app{};
    app.sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName   = m_desc.appName.c_str();
    app.applicationVersion = m_desc.appVersion;
    app.pEngineName        = m_desc.engineName.c_str();
    app.engineVersion      = m_desc.engineVersion;
    // Requisito 5B.6: Vulkan 1.1 é o alvo mínimo; 1.2/1.3 NÃO são exigidos.
    // Se um driver 1.0 não aceitar 1.1, tenta-se 1.0 como alternativa e
    // regista-se a degradação; nunca se pede versão superior na instância.
    static const u32 kInstanceApiCandidates[] = {
        VK_API_VERSION_1_1, VK_API_VERSION_1_0
    };

    VkInstanceCreateInfo ci{};
    ci.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo        = &app;
    ci.enabledLayerCount       = static_cast<u32>(activeLayers.size());
    ci.ppEnabledLayerNames     = activeLayers.data();
    ci.enabledExtensionCount   = static_cast<u32>(extensions.size());
    ci.ppEnabledExtensionNames = extensions.empty() ? nullptr : extensions.data();

    VkResult r = VK_ERROR_INITIALIZATION_FAILED;
    for (u32 attempt = 0; attempt < 2; ++attempt)
    {
        app.apiVersion = kInstanceApiCandidates[attempt];
        r = vkCreateInstance(&ci, nullptr, &m_instance);
        if (r == VK_SUCCESS)
        {
            VR_LOGI("vkCreateInstance ok (api=%u.%u, ext=%u, layers=%u)",
                    VK_VERSION_MAJOR(app.apiVersion), VK_VERSION_MINOR(app.apiVersion),
                    static_cast<u32>(extensions.size()),
                    static_cast<u32>(activeLayers.size()));
            break;
        }
        m_instance = VK_NULL_HANDLE;
        const std::string note =
            std::string("vkCreateInstance api ") +
            std::to_string(VK_VERSION_MAJOR(app.apiVersion)) + "." +
            std::to_string(VK_VERSION_MINOR(app.apiVersion)) +
            " falhou: " + VkResultToString(r);
        m_trace.notes.push_back(note);
        VR_LOGE("%s", note.c_str());
    }
    if (r != VK_SUCCESS) return false;

    m_trace.validationLayersActive = static_cast<u32>(activeLayers.size());

    // carregar extension entrypoints da instância criada
    volkLoadInstance(m_instance);

    if (debugUtils && !activeLayers.empty())
    {
        VkDebugUtilsMessengerCreateInfoEXT dbg{};
        dbg.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        dbg.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT
                            | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        dbg.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
                        | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
                        | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        dbg.pfnUserCallback = DebugCallback;
        vkCreateDebugUtilsMessengerEXT(m_instance, &dbg, nullptr, &m_debugMessenger);
    }
    return true;
}

// -------------------------------------------------------- private: physical device

bool RendererContext::PickPhysicalDevice()
{
    u32 deviceCount = 0;
    VkResult r = vkEnumeratePhysicalDevices(m_instance, &deviceCount, nullptr);
    if (r != VK_SUCCESS || deviceCount == 0)
    {
        m_trace.physicalDevicesFound = 0;
        const std::string note =
            std::string("vkEnumeratePhysicalDevices: ") + VkResultToString(r) +
            " (nenhum dispositivo fisico Vulkan; sem ICD/GPU)";
        m_trace.notes.push_back(note);
        VR_LOGE("%s", note.c_str());
        return false;
    }
    m_trace.physicalDevicesFound = deviceCount;
    VR_LOGI("GPUs Vulkan enumeradas: %u", deviceCount);

    std::vector<VkPhysicalDevice> devices(deviceCount);
    vkEnumeratePhysicalDevices(m_instance, &deviceCount, devices.data());

    PhysicalDeviceInfo best{};
    u32 bestScore = 0;
    for (VkPhysicalDevice dev : devices)
    {
        PhysicalDeviceInfo info{};
        info.handle = dev;

        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(dev, &props);
        info.name          = props.deviceName;
        info.type          = props.deviceType;
        info.apiVersion    = props.apiVersion;
        info.driverVersion = props.driverVersion;

        VR_LOGI("GPU candidata: %s | api=%u.%u.%u driver=0x%lx type=%d",
                info.name.c_str(),
                VK_VERSION_MAJOR(info.apiVersion), VK_VERSION_MINOR(info.apiVersion),
                VK_VERSION_PATCH(info.apiVersion),
                static_cast<unsigned long>(info.driverVersion),
                static_cast<int>(info.type));

        // memória local
        VkPhysicalDeviceMemoryProperties mem{};
        vkGetPhysicalDeviceMemoryProperties(dev, &mem);
        for (u32 i = 0; i < mem.memoryHeapCount; ++i)
            if (mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                info.deviceLocalMemory += mem.memoryHeaps[i].size;

        // família de fila gráfica
        u32 familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &familyCount, families.data());
        for (u32 i = 0; i < familyCount; ++i)
        {
            if (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
            {
                info.graphicsQueueFamily = i;
                break;
            }
        }
        if (info.graphicsQueueFamily == VK_QUEUE_FAMILY_IGNORED)
            continue; // sem fila gráfica: inútil para nós

        const u32 score = ScoreDevice(info, m_desc.requireDiscreteGPU);
        if (score > bestScore) { bestScore = score; best = info; }
    }

    if (best.handle == VK_NULL_HANDLE)
    {
        m_trace.notes.push_back("dispositivos encontrados, mas nenhum com fila grafica utilizavel");
        return false;
    }

    m_physical = best;
    VR_LOGI("GPU selecionada: %s | api=%u.%u | fila grafica=%u | VRAM=%.1f MiB",
            best.name.c_str(),
            VK_VERSION_MAJOR(best.apiVersion), VK_VERSION_MINOR(best.apiVersion),
            best.graphicsQueueFamily,
            static_cast<double>(best.deviceLocalMemory) / (1024.0 * 1024.0));
    return true;
}

// -------------------------------------------------------- private: logical device

bool RendererContext::CreateLogicalDevice()
{
    const f32 priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = m_physical.graphicsQueueFamily;
    queueInfo.queueCount       = 1;
    queueInfo.pQueuePriorities = &priority;

    // funcionalidades: M7 FIX B — wideLines para o pipeline de linhas
    // (gizmos de 1px eram subpíxel em ecrãs de densidade 2.75x: linha
    // invisível). A maioria dos GPUs suporta >=4.0 (limite consultado no
    // CreateDevicePipeline/LinePipeline do RenderSystem).
    VkPhysicalDeviceFeatures features{};
    features.wideLines = VK_TRUE;

    // swapchain é obrigatória para apresentar (marco 2) — verificar suporte
    const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    u32 extCount = 0;
    vkEnumerateDeviceExtensionProperties(m_physical.handle, nullptr, &extCount, nullptr);
    std::vector<VkExtensionProperties> available(extCount);
    if (extCount > 0)
        vkEnumerateDeviceExtensionProperties(m_physical.handle, nullptr, &extCount, available.data());
    bool hasSwapchain = false;
    for (const auto& e : available)
        if (std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) { hasSwapchain = true; break; }
    if (!hasSwapchain)
    {
        m_trace.notes.push_back("dispositivo sem VK_KHR_swapchain — apresentacao indisponivel");
        VR_LOGE("dispositivo '%s' sem VK_KHR_SWAPCHAIN_EXTENSION_NAME",
                m_physical.name.c_str());
        return false;
    }
    VR_LOGI("device extensions pedidas: VK_KHR_swapchain (features core/1.1, sem opcionais 1.2+)");

    VkDeviceCreateInfo ci{};
    ci.sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    ci.queueCreateInfoCount    = 1;
    ci.pQueueCreateInfos       = &queueInfo;
    ci.pEnabledFeatures        = &features;
    ci.enabledExtensionCount   = 1;
    ci.ppEnabledExtensionNames = deviceExtensions;

    VkResult r = vkCreateDevice(m_physical.handle, &ci, nullptr, &m_device);
    if (r != VK_SUCCESS)
    {
        const std::string note =
            std::string("vkCreateDevice falhou: ") + VkResultToString(r);
        m_trace.notes.push_back(note);
        VR_LOGE("%s (family=%u)", note.c_str(), m_physical.graphicsQueueFamily);
        return false;
    }

    volkLoadDevice(m_device);
    vkGetDeviceQueue(m_device, m_physical.graphicsQueueFamily, 0, &m_graphicsQueue);
    VR_LOGI("vkCreateDevice ok; fila grafica familia=%u",
            m_physical.graphicsQueueFamily);
    return true;
}

// ---------------------------------------------------------------- descrição

std::string RendererContext::DescribeState() const
{
    switch (m_state)
    {
        case RendererState::Uninitialized: return "nao inicializado";
        case RendererState::Failed:        return "falhou na inicializacao";
        case RendererState::LoaderReady:   return "loader Vulkan pronto";
        case RendererState::InstanceReady: return "instancia Vulkan pronta (sem GPU)";
        case RendererState::DeviceReady:   return "dispositivo pronto";
        case RendererState::SurfaceReady:  return "superficie pronta";
    }
    return "desconhecido";
}

// ------------------------------------------------------- injeção de diagnóstico

void SetDiagnostics(vd::DiagnosticsHub* hub)
{
    g_hub = hub;
}

} // namespace vygo::vr
