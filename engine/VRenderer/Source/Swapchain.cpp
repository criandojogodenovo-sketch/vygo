// VYGO Engine — VRenderer/Source/Swapchain.cpp

#include "VRenderer/Swapchain.hpp"

#include "VDiagnostics/Diagnostics.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>

#if defined(__ANDROID__)
#include <android/log.h>
#define SW_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#define SW_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "VYGO", __VA_ARGS__)
#define SW_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VYGO", __VA_ARGS__)
#else
#define SW_LOGI(...) ((void)0)
#define SW_LOGW(...) ((void)0)
#define SW_LOGE(...) ((void)0)
#endif

namespace vygo::vr
{

namespace
{
vd::DiagnosticsHub* g_swHub = nullptr;

u32 ClampU32(u32 v, u32 lo, u32 hi) { return std::max(lo, std::min(v, hi)); }
}

void SetSwapchainDiagnostics(vd::DiagnosticsHub* hub) { g_swHub = hub; }

// ------------------------------------------------------------ formato depth

VkFormat Swapchain::PickDepthFormat(VkPhysicalDevice pd)
{
    const VkFormat candidates[] = {VK_FORMAT_D32_SFLOAT,
                                   VK_FORMAT_D24_UNORM_S8_UINT,
                                   VK_FORMAT_D32_SFLOAT_S8_UINT,
                                   VK_FORMAT_D16_UNORM};
    for (VkFormat f : candidates)
    {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(pd, f, &props);
        if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
            return f;
    }
    return VK_FORMAT_D16_UNORM; // último recurso
}

VkFormat Swapchain::QuerySurfaceFormat(VkPhysicalDevice pd, VkSurfaceKHR surface)
{
    u32 count = 0;
    if (vkGetPhysicalDeviceSurfaceFormatsKHR(pd, surface, &count, nullptr) != VK_SUCCESS || count == 0)
        return VK_FORMAT_UNDEFINED;
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(pd, surface, &count, formats.data());
    for (const auto& f : formats)
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM &&
            f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            return f.format;
    return formats[0].format;
}

// ------------------------------------------------------------------- create

bool Swapchain::Create(VkPhysicalDevice physicalDevice, VkDevice device,
                       VkSurfaceKHR surface, u32 graphicsFamily, u32 presentFamily,
                       u32 width, u32 height, bool vsync,
                       VkRenderPass renderPass, std::string* outError)
{
    m_physical = physicalDevice;
    m_device = device;
    m_surface = surface;
    m_graphicsFamily = graphicsFamily;
    m_presentFamily = presentFamily;
    m_vsync = vsync;
    m_renderPass = renderPass;

    return CreateInternal(width, height, outError);
}

bool Swapchain::Recreate(u32 width, u32 height, std::string* outError)
{
    if (m_device == VK_NULL_HANDLE || m_surface == VK_NULL_HANDLE)
    {
        if (outError) *outError = "swapchain sem device/surface";
        return false;
    }
    vkDeviceWaitIdle(m_device);
    Destroy();
    return CreateInternal(width, height, outError);
}

bool Swapchain::CreateInternal(u32 width, u32 height, std::string* outError)
{
    auto fail = [&](const std::string& msg)
    {
        if (outError) *outError = msg;
        if (g_swHub)
            g_swHub->Report(vd::Severity::Error, VYGO_DIAG_CODE(Renderer, 20), "swapchain: " + msg);
        return false;
    };

    // ---- capacidades da superfície
    SwapchainSupport sup;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physical, m_surface, &sup.caps);

    u32 fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physical, m_surface, &fmtCount, nullptr);
    sup.formats.resize(fmtCount);
    if (fmtCount > 0)
        vkGetPhysicalDeviceSurfaceFormatsKHR(m_physical, m_surface, &fmtCount, sup.formats.data());

    u32 pmCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_physical, m_surface, &pmCount, nullptr);
    sup.presentModes.resize(pmCount);
    if (pmCount > 0)
        vkGetPhysicalDeviceSurfacePresentModesKHR(m_physical, m_surface, &pmCount, sup.presentModes.data());

    if (!sup.Adequate()) return fail("superficie sem formatos/present modes");

    // ---- formato de cor: preferir sRGB não-linear B8G8R8A8
    VkSurfaceFormatKHR chosen = sup.formats[0];
    for (const auto& f : sup.formats)
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM &&
            f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            chosen = f;
            break;
        }
    m_format = chosen.format;

    // ---- present mode: FIFO (garantido) ; MAILBOX se vsync off e disponível
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (!m_vsync)
    {
        for (VkPresentModeKHR pm : sup.presentModes)
            if (pm == VK_PRESENT_MODE_MAILBOX_KHR) { presentMode = pm; break; }
    }

    // ---- extent
    VkExtent2D extent = sup.caps.currentExtent;
    if (extent.width == std::numeric_limits<u32>::max()) // janela decide
    {
        extent.width  = ClampU32(width,  sup.caps.minImageExtent.width,  sup.caps.maxImageExtent.width);
        extent.height = ClampU32(height, sup.caps.minImageExtent.height, sup.caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0)
    {
        // janela minimizada: swapchain fica inválida até próximo resize
        return false; // sem erro: estado transitório
    }
    m_extent = extent;

    // ---- contagem de imagens: min+1 (triple buffer quando suportado)
    u32 imageCount = sup.caps.minImageCount + 1;
    if (sup.caps.maxImageCount > 0 && imageCount > sup.caps.maxImageCount)
        imageCount = sup.caps.maxImageCount;

    // ---- família de filas (gráficos != apresentação => concurrent)
    const u32 families[] = {m_graphicsFamily, m_presentFamily};
    const bool sharing = (m_graphicsFamily != m_presentFamily);

    VkSwapchainCreateInfoKHR ci{};
    ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    ci.surface = m_surface;
    ci.minImageCount = imageCount;
    ci.imageFormat = m_format;
    ci.imageColorSpace = chosen.colorSpace;
    ci.imageExtent = m_extent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = sharing ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE;
    ci.queueFamilyIndexCount = sharing ? 2u : 0u;
    ci.pQueueFamilyIndices = sharing ? families : nullptr;
    // ---- T3: preTransform. ANTES usávamos currentTransform — em Android
    // isso é tipicamente 90°/270° (o display nativo é portrait): sem rodar
    // o CONTEÚDO, a cena e a UI apareciam rodadas 90° e esticadas.
    // Estratégia: IDENTITY se suportado (o compositor roda; custo zero);
    // senão ACEITAMOS currentTransform e o RenderSystem PRÉ-RODA a
    // renderização (viewport/scissor + aspecto) — nunca conteúdo rodado
    // a dobrar nem esticado.
    m_preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    if ((sup.caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) == 0)
    {
        m_preTransform = sup.caps.currentTransform;
        SW_LOGW("surface sem IDENTITY: preTransform=%u (pré-rotação no renderer)",
                static_cast<unsigned>(m_preTransform));
    }
    ci.preTransform = m_preTransform;
    ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    ci.presentMode = presentMode;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = VK_NULL_HANDLE;

    {
        const VkResult sr = vkCreateSwapchainKHR(m_device, &ci, nullptr, &m_swapchain);
        if (sr != VK_SUCCESS)
        {
            SW_LOGE("vkCreateSwapchainKHR VkResult=%d format=%d extent=%ux%u mode=%d",
                    static_cast<int>(sr), static_cast<int>(m_format),
                    m_extent.width, m_extent.height, static_cast<int>(presentMode));
            return fail(std::string("vkCreateSwapchainKHR falhou VkResult=") +
                        std::to_string(static_cast<int>(sr)));
        }
        SW_LOGI("swapchain criada: format=%d extent=%ux%u mode=%d images=%u",
                static_cast<int>(m_format), m_extent.width, m_extent.height,
                static_cast<int>(presentMode), imageCount);
    }

    // ---- imagens + views
    u32 imgCount = 0;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &imgCount, nullptr);
    m_images.resize(imgCount);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &imgCount, m_images.data());

    m_views.resize(imgCount);
    for (u32 i = 0; i < imgCount; ++i)
    {
        VkImageViewCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = m_images[i];
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = m_format;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount = 1;
        vi.subresourceRange.layerCount = 1;
        if (vkCreateImageView(m_device, &vi, nullptr, &m_views[i]) != VK_SUCCESS)
            return fail("vkCreateImageView falhou");
    }

    // ---- depth buffer
    m_depthFormat = PickDepthFormat(m_physical);

    VkImageCreateInfo di{};
    di.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    di.imageType = VK_IMAGE_TYPE_2D;
    di.format = m_depthFormat;
    di.extent = {m_extent.width, m_extent.height, 1};
    di.mipLevels = 1;
    di.arrayLayers = 1;
    di.samples = VK_SAMPLE_COUNT_1_BIT;
    di.tiling = VK_IMAGE_TILING_OPTIMAL;
    di.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (vkCreateImage(m_device, &di, nullptr, &m_depthImage) != VK_SUCCESS)
        return fail("vkCreateImage (depth) falhou");

    VkMemoryRequirements memReq{};
    vkGetImageMemoryRequirements(m_device, m_depthImage, &memReq);

    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties(m_physical, &memProps);
    u32 memType = std::numeric_limits<u32>::max();
    for (u32 i = 0; i < memProps.memoryTypeCount; ++i)
        if ((memReq.memoryTypeBits & (1u << i)) &&
            (memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
        {
            memType = i;
            break;
        }
    if (memType == std::numeric_limits<u32>::max())
        return fail("sem memory type para depth");

    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = memReq.size;
    ai.memoryTypeIndex = memType;
    if (vkAllocateMemory(m_device, &ai, nullptr, &m_depthMemory) != VK_SUCCESS)
        return fail("vkAllocateMemory (depth) falhou");
    vkBindImageMemory(m_device, m_depthImage, m_depthMemory, 0);

    VkImageViewCreateInfo dvi{};
    dvi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    dvi.image = m_depthImage;
    dvi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    dvi.format = m_depthFormat;
    dvi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    dvi.subresourceRange.levelCount = 1;
    dvi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(m_device, &dvi, nullptr, &m_depthView) != VK_SUCCESS)
        return fail("vkCreateImageView (depth) falhou");

    // ---- framebuffers
    m_framebuffers.resize(imgCount);
    for (u32 i = 0; i < imgCount; ++i)
    {
        const VkImageView attachments[] = {m_views[i], m_depthView};
        VkFramebufferCreateInfo fb{};
        fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass = m_renderPass;
        fb.attachmentCount = 2;
        fb.pAttachments = attachments;
        fb.width = m_extent.width;
        fb.height = m_extent.height;
        fb.layers = 1;
        if (vkCreateFramebuffer(m_device, &fb, nullptr, &m_framebuffers[i]) != VK_SUCCESS)
            return fail("vkCreateFramebuffer falhou");
    }

    return true;
}

// ------------------------------------------------------------------ destroy

void Swapchain::Destroy()
{
    if (m_device == VK_NULL_HANDLE) return;
    for (VkFramebuffer fb : m_framebuffers)
        if (fb) vkDestroyFramebuffer(m_device, fb, nullptr);
    m_framebuffers.clear();
    if (m_depthView)   { vkDestroyImageView(m_device, m_depthView, nullptr); m_depthView = VK_NULL_HANDLE; }
    if (m_depthImage)  { vkDestroyImage(m_device, m_depthImage, nullptr); m_depthImage = VK_NULL_HANDLE; }
    if (m_depthMemory) { vkFreeMemory(m_device, m_depthMemory, nullptr); m_depthMemory = VK_NULL_HANDLE; }
    for (VkImageView v : m_views)
        if (v) vkDestroyImageView(m_device, v, nullptr);
    m_views.clear();
    m_images.clear();
    if (m_swapchain) { vkDestroySwapchainKHR(m_device, m_swapchain, nullptr); m_swapchain = VK_NULL_HANDLE; }
}

// ------------------------------------------------------- acquire / present

bool Swapchain::AcquireNext(VkSemaphore imageAvailable, u32* outIndex,
                            bool* outRecreate, bool* outSurfaceLost)
{
    *outRecreate = false;
    if (outSurfaceLost != nullptr) *outSurfaceLost = false;
    // Bloco 1: swapchain destruída (RecreateSurface falhou / em curso) —
    // nunca se chama vkAcquireNextImageKHR com VK_NULL_HANDLE (UB/crash
    // no driver; era o fecho ao voltar do selector SAF no Android).
    if (m_device == VK_NULL_HANDLE || m_swapchain == VK_NULL_HANDLE ||
        m_surface == VK_NULL_HANDLE)
        return false;
    const VkResult r = vkAcquireNextImageKHR(m_device, m_swapchain, UINT64_MAX,
                                             imageAvailable, VK_NULL_HANDLE, outIndex);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { *outRecreate = true; return false; }
    // P3 (ecrã escuro)/P5 (auditoria): superfície destruída pelo Android
    // (selector SAF/minimizar recriam o ANativeWindow). NÃO se recria a
    // swapchain AQUI sobre a superfície morta (vkGetPhysicalDevice-
    // SurfaceFormatsKHR devolvia 0 formatos => "superficie sem formatos"
    // => swapchain destruída para sempre): o RenderFrame trata o
    // SURFACE_LOST à parte — espera por uma superfície VÁLIDA e recria
    // UMA VEZ pela plataforma (RecreateSurface cria a VkSurfaceKHR
    // primeiro; falhou => mantém o render suspenso até ao próximo
    // restauro da janela).
    if (r == VK_ERROR_SURFACE_LOST_KHR || r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT)
    {
        std::printf("[VYGO] P3: acquire %s — swapchain a recriar\n",
                    r == VK_ERROR_SURFACE_LOST_KHR
                        ? "VK_ERROR_SURFACE_LOST" : "FULLSCREEN_EXCLUSIVE_LOST");
        if (g_swHub)
            g_swHub->Report(vd::Severity::Warning,
                            VYGO_DIAG_CODE(Renderer, 21),
                            std::string("acquire: superfície perdida (") +
                            (r == VK_ERROR_SURFACE_LOST_KHR
                                 ? "SURFACE_LOST" : "EXCLUSIVE_LOST") +
                            ") — à espera de superfície válida (recriação única)", VYGO_SRC());
        *outRecreate = false; // P5: a swapchain SÓ não é suficiente
        if (outSurfaceLost != nullptr) *outSurfaceLost = true;
        return false;
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return false;

    // T3: rotação (180°/90°/270°) nem sempre gera VK_ERROR_OUT_OF_DATE —
    // o Android pode entregar apenas SUBOPTIMAL (ou nada). Comparar o
    // estado ATUAL da surface com o da swapchain ativa: extent mudou
    // (resize/rotação) => recriar com o extent novo e reavaliar o
    // transform (CreateInternal volta a preferir IDENTITY).
    if (m_surface != VK_NULL_HANDLE && m_physical != VK_NULL_HANDLE)
    {
        VkSurfaceCapabilitiesKHR caps{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physical, m_surface,
                                                      &caps) == VK_SUCCESS)
        {
            const bool extentChanged =
                caps.currentExtent.width != m_extent.width ||
                caps.currentExtent.height != m_extent.height;
            // T3: transform mudou?
            //  - fallback (sem IDENTITY: preTransform==currentTransform):
            //    qualquer mudança de currentTransform (ex.: flip 180°
            //    90↔270) exige recriar com o transform novo;
            //  - preTransform==IDENTITY: o compositor roda sozinho —
            //    mudanças de currentTransform são irrelevantes (nada a
            //    fazer; o conteúdo continua correto).
            const bool transformChanged =
                m_preTransform != VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR &&
                caps.currentTransform != m_preTransform;
            if (extentChanged || transformChanged)
            {
                *outRecreate = true;
                return false;
            }
        }
    }
    return true;
}

bool Swapchain::Present(VkQueue queue, u32 imageIndex, VkSemaphore renderFinished,
                        bool* outRecreate)
{
    *outRecreate = false;
    VkPresentInfoKHR pi{};
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &renderFinished;
    pi.swapchainCount = 1;
    pi.pSwapchains = &m_swapchain;
    pi.pImageIndices = &imageIndex;

    VkResult results[1] = {VK_SUCCESS};
    pi.pResults = results;

    const VkResult r = vkQueuePresentKHR(queue, &pi);

    // FASE1/P1.8: SUBOPTIMAL NÃO recria por aqui. Com preTransform=
    // IDENTITY (preferido desde o M10/T3) muitos drivers Android
    // reportam SUBOPTIMAL em TODOS os presents (o display nativo está
    // rodado e o compositor roda) — recriar aqui era recriar a swapchain
    // a CADA frame. A recriação real é decidida no AcquireNext, que
    // compara extent/transform da surface (mudança efetiva) além do
    // OUT_OF_DATE. SUBOPTIMAL isolado = apresentável, segue o frame.
    if (r == VK_ERROR_OUT_OF_DATE_KHR || results[0] == VK_ERROR_OUT_OF_DATE_KHR)
    {
        *outRecreate = true;
        return false;
    }
    // SUBOPTIMAL no present: frame válido; a verificação de estado no
    // próximo AcquireNext decide se há mesmo algo a refazer.
    return (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR);
}

} // namespace vygo::vr
